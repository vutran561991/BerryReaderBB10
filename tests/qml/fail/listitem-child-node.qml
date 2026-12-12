// expect: ListItem.data used below the list item's root
// Cascades gives the ListItem attached object to the root of a list item only; on a child node
// ListItem.data is undefined (device log 2026-12-01, main.qml grid cells without titles).
import bb.cascades 1.3

Page {
    ListView {
        listItemComponents: [
            ListItemComponent {
                type: "a"
                CustomListItem {
                    id: cell
                    Container {
                        Label { text: ListItem.data.title }
                    }
                }
            }
        ]
    }
}
