#include "crimson/editor/list_edits.hpp"

#include <crimson/reflection/any_value.hpp>

namespace crimson::editor
{
    // Gives the element at to the value of the one at from
    static void Assign(const ListAccess& list, MutAnyPtr value, size_t to, size_t from)
    {
        list.Element->Object.Assign(list.MutableAt(value, to), list.At(value, from));
    }

    void ApplyListEdit(const ListAccess& list, MutAnyPtr value, const ui::props::ListEdit& edit)
    {
        using Change = ui::props::ListEdit::Change;
        const size_t size = list.Size(value);

        if (edit.What == Change::Add)
        {
            list.Resize(value, size + 1);
            return;
        }

        if (edit.Index >= size || (edit.What == Change::Move && edit.To >= size))
            return;

        if (edit.What == Change::Remove)
        {
            for (size_t index = edit.Index; index + 1 < size; ++index)
                Assign(list, value, index, index + 1);

            list.Resize(value, size - 1);
            return;
        }

        const AnyValue moved = AnyValue::CopyOf(list.At(value, edit.Index));
        if (!moved)
            return;

        // What is between moves one towards where the entry was
        for (size_t index = edit.Index; index < edit.To; ++index)
            Assign(list, value, index, index + 1);

        for (size_t index = edit.Index; index > edit.To; --index)
            Assign(list, value, index, index - 1);

        list.Element->Object.Assign(list.MutableAt(value, edit.To), moved.View());
    }
}
