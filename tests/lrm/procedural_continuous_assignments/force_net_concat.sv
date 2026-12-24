// 10.6.2: a concatenation of nets and constant selects of nets can be forced and
// released.
module top;
  logic [3:0] x = 4'b1101;
  logic [5:0] d = 6'b000000;
  wire p;
  wire [3:0] w;
  wire t;

  assign p = d[5];
  assign w = d[4:1];
  assign t = d[0];

  initial begin
    #1 force {p, w[2:1], t} = x;
    #1 $display("forced: %b %b %b", p, w, t);
    x = 4'b0010;
    #1 $display("x changed: %b %b %b", p, w, t);
    d = 6'b111111;
    #1 $display("drivers changed: %b %b %b", p, w, t);
    release {p, w[2:1], t};
    #1 $display("released: %b %b %b", p, w, t);
  end
endmodule
