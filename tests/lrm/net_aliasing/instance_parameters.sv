// Each instance has its own nets, and its own parameter decides which alias
// it contains and which bits a select names.
module child #(P = 1) (input d);
  wire a, x, y;
  wire [3:0] bus;
  wire [1:0] n;
  assign a = d;
  assign n = 2'b10;
  if (P) alias a = x;
  else alias a = y;
  alias bus[P +: 2] = n;
endmodule

module top;
  child #(1) u1(1'b1);
  child #(0) u0(1'b0);

  initial begin
    #1 $display("P=1: x=%b y=%b bus=%b", u1.x, u1.y, u1.bus);
    $display("P=0: x=%b y=%b bus=%b", u0.x, u0.y, u0.bus);
    $finish;
  end
endmodule
