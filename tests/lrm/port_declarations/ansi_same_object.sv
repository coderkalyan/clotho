// ANSI ports can share one object: an input and an output, a ref and an output, a
// port and a select of it, or two outputs that overlap.
module through(input .in(n), output .out(n));
  wire n;
endmodule

module mirror(ref .r(v), output .q(v));
  int v;
endmodule

module low(input [7:0] a, output .lo(a[3:0]));
endmodule

module overlap(output .lo(r[3:0]), output .mid(r[5:2]), input wire [7:0] d);
  logic [7:0] r;
  assign r = d;
endmodule

module top;
  logic in;
  wire out;
  int v, q;
  logic [7:0] a, d;
  wire [3:0] alo, dlo, dmid;
  through u1(.in(in), .out(out));
  mirror u2(.r(v), .q(q));
  low u3(.a(a), .lo(alo));
  overlap u4(.lo(dlo), .mid(dmid), .d(d));
  task show();
    #1;
    $display("input and output %b", out);
    $display("ref and output %0d", q);
    $display("port and its select %h", alo);
    $display("overlapping outputs %b %b", dlo, dmid);
  endtask
  initial begin
    in = 1'b1;
    v = 7;
    a = 8'h5c;
    d = 8'b0110_1101;
    show();
    in = 1'b0;
    v = 9;
    a = 8'h53;
    d = 8'b1001_0110;
    show();
  end
endmodule
