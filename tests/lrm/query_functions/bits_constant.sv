// 20.6.2: $bits of a fixed-size type is an elaboration-time constant, also
// when the operand is a variable.
module top;
  typedef struct {
    logic     valid;
    bit [8:1] data;
  } MyType;
  typedef bit [$bits(MyType):1] MyBits;
  MyBits       b;
  MyType       s;
  logic [11:0] v;
  localparam int W = $bits(v);
  localparam int S = $bits(s);
  wire [$bits(v)-1:0] n = '1;
  string branch;
  if ($bits(v) == 12) begin : g
    initial branch = "twelve";
  end
  else begin : g
    initial branch = "other";
  end
  initial begin
    #1;
    b = '1;
    $display("typedef %b", b);
    $display("net %b", n);
    $display("localparam %0d %0d", W, S);
    $display("generate %s", branch);
  end
endmodule
