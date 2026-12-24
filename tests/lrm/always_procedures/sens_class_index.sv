// 9.2.2.2.1: in obj.arr[i], the reference to the object adds nothing to the list,
// but i is a variable read in its own right. The clause leaves i open; it is a
// ruling.
module top;
  class C;
    int arr [2] = '{5, 6};
  endclass

  C obj = new;
  int i, y;

  always_comb y = obj.arr[i];

  initial begin
    #1 i = 1;
    #1 $display("i changed: y=%0d", y);
  end
endmodule
