// A member may select an array element, a struct member and a range of it.
// s[0] and m differ in data type but not in net type.
module top;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } pair_t;
  wire pair_t s [0:1];
  wire [7:0] m;
  wire [1:0] n;
  assign m = 8'h6c;
  assign n = 2'b10;
  alias s[0] = m;
  alias s[1].hi[3:2] = n;

  initial begin
    #1 $display("element: s[0]=%b", s[0]);
    $display("element, member and range: s[1]=%b", s[1]);
    $finish;
  end
endmodule
