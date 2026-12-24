// 16.4, 16.4.1: the element that a ref actual names and the object of a method call are
// chosen when the assertion executes; the contents of the element are read later.
module top;
  class Item;
    int id;
    function new(int i);
      id = i;
    endfunction
    function void report();
      $display("object: %0d", id);
    endfunction
  endclass
  Item first = new(1);
  Item second = new(2);
  Item obj;
  int arr [2] = '{10, 20};
  int i;
  function automatic void show(const ref int r);
    $display("arr[i]: %0d", r);
  endfunction
  initial begin
    #1 i = 0;
    a1: assert #0 (0) else show(arr[i]);
    i = 1;
    arr[0] = 11;
    #1 obj = first;
    a2: assert #0 (0) else obj.report();
    obj = second;
    #1 $finish;
  end
endmodule
