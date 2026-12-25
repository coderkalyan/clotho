// 20.6.2, 6.24.3: the definition of bit-stream types is recursive, so a handle
// inside an object adds the size of its own object.
class N;
  int v;
  N   next;
endclass

module top;
  N x;
  initial begin
    x = new;
    $display("one object %0d", $bits(x));
    x.next = new;
    $display("two objects %0d", $bits(x));
  end
endmodule
