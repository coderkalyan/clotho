// 25.5.4: the bits of a port that is a part-select are numbered from n-1 down to
// 0, whatever the bounds of the select. A port that is a whole variable or an
// array element keeps the declared range.
interface bus;
  logic [7:0] d = 8'b1000_0111;
  logic [0:7] a = 8'b1000_0111;
  logic [0:3] w = 4'b1000;
  logic [0:3] m [0:1];
  logic [7:0] o;
  modport mp (input .D(d[7:4]), .A(a[0:3]), .W(w), .E(m[1]), output .O(o[7:4]));
endinterface

module show (bus.mp p);
  initial begin
    #1 $display("descending select: [3]=%b [0]=%b", p.D[3], p.D[0]);
    $display("ascending select: [3]=%b [0]=%b", p.A[3], p.A[0]);
    $display("whole variable: [0]=%b [3]=%b", p.W[0], p.W[3]);
    $display("array element: [0]=%b [3]=%b", p.E[0], p.E[3]);
    p.O = 4'b0000;
    p.O[0] = 1'b1;
    #1 $display("written select: %b", top.b.o[7:4]);
  end
endmodule

module top;
  bus b();
  show u(.p(b));
  initial b.m[1] = 4'b1000;
endmodule
