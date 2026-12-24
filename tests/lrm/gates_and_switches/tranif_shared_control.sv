// 4.9.5: two switches with one control hand a node over within a time step. For an unknown
// control every combination counts, including both off, although no known control gives that.
module top;
  logic va, vb, c;
  wire a, b, o;
  assign a = va;
  assign b = vb;
  tranif0 t1 (a, o, c);
  tranif1 t2 (b, o, c);
  initial begin
    va = 1'b1; vb = 1'b0; c = 1'b0;
    #1 $display("a=1 b=0 c=0 : %b", o);
    c = 1'b1;
    $strobe("a=1 b=0 c=1 : %b", o);
    #1 vb = 1'b1; c = 1'bx;
    #1 $display("a=1 b=1 c=x : %b", o);
  end
endmodule
