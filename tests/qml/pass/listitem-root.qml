// ListItem on the list item's root, and through the root id on its children, is valid.
import bb.cascades 1.3

Page {
    ListView {
        listItemComponents: [
            ListItemComponent {
                type: "a"
                CustomListItem {
                    id: cell
                    property string title: ListItem.data.title
                    property variant owner: ListItem.view
                    Container {
                        Label { text: cell.ListItem.data.title }
                        Label { text: cell.title }
                    }
                }
            }
        ]
    }
}
