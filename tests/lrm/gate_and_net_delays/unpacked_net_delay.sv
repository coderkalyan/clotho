// 6.7.1, 28.16: the net delay of an unpacked array or structure net holds for every
// element and member; an undriven tri1 element is pulled to 1 (6.6.5).
module top;
  typedef struct { logic a; logic [1:0] b; } pair_t;
  logic [3:0] x = 4'b0000, y = 4'b0000;
  pair_t v = '{1'b0, 2'b01};
  wire [3:0] #5 w [0:1];
  tri1 [3:0] #5 t [0:1];
  wire pair_t #5 s;
  assign w[0] = x;
  assign w[1] = y;
  assign s = v;
  initial begin
    #100 $display("undriven tri1: %b %b", t[0], t[1]);
    x = 4'b1010;
    y = 4'b0101;
    v = '{1'b1, 2'b10};
    #4 $display("%0d array: %b %b", $time, w[0], w[1]);
    $display("%0d structure: %b %b", $time, s.a, s.b);
    #2 $display("%0d array: %b %b", $time, w[0], w[1]);
    $display("%0d structure: %b %b", $time, s.a, s.b);
    $finish;
  end
endmodule
