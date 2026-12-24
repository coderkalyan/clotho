// 10.4.2: an element of a dynamic array is barred when the array is a property too.
module top;
  class C;
    int d [];
  endclass

  C h;

  initial begin
    h = new;
    h.d = new[2];
    h.d[0] <= 1;
  end
endmodule
