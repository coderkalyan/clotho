// 16.8 by 16.12: names in the body and in a default actual resolve where the
// property is declared; names in an actual resolve at the instance.
module top;
  bit clk;
  logic [3:0] v = 15;
  logic [3:0] limit = 4;
  int t;
  bit [0:3] fail_body, fail_default, fail_actual;

  bit [0:3][3:0] vs = 16'h3592;

  property below_body(x);
    x < limit;
  endproperty

  property below(x, y = limit);
    x < y;
  endproperty

  if (1) begin : inner
    logic [3:0] v;
    logic [3:0] limit = 8;
    a_body: assert property (@(posedge clk) below_body(v))
      else fail_body[t] = 1;
    a_default: assert property (@(posedge clk) below(v))
      else fail_default[t] = 1;
    a_actual: assert property (@(posedge clk) below(v, limit))
      else fail_actual[t] = 1;
  end

  initial begin
    for (t = 0; t < 4; t++) begin
      inner.v = vs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("body    fail %b", fail_body);
    $display("default fail %b", fail_default);
    $display("actual  fail %b", fail_actual);
  end
endmodule
