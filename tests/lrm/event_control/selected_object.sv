// 9.4.2: a member of an object that is an array element is that of the object
// selected. A change in another element's object is no event.
class Item;
  bit raised;
endclass

module top;
  Item aa [string];
  Item q [$];
  Item arr [2];
  Item first, second;
  string k = "x";

  initial begin
    aa["x"] = new;
    aa["y"] = new;
    first = new;
    second = new;
    q.push_back(first);
    q.push_back(second);
    arr[0] = new;
    arr[1] = new;

    fork
      forever @(aa[k].raised) $display("associative array at %0d", $time);
      forever @(q[0].raised) $display("queue at %0d", $time);
      forever @(arr[1].raised) $display("fixed array at %0d", $time);
    join_none

    #1 aa["y"].raised = 1;  // not selected
    #1 aa["x"].raised = 1;  // t=2
    #2 second.raised = 1;   // t=4, not selected
    #1 first.raised = 1;    // t=5
    #1 arr[0].raised = 1;   // not selected
    #1 arr[1].raised = 1;   // t=7
  end
endmodule
