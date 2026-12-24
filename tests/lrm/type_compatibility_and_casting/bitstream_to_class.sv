// A class cannot be the destination of a bit-stream cast.
module top;
  class C;
    int x;
  endclass
  C o;
  int i;
  initial begin
    o = C'(i);
    $display("done");
  end
endmodule
