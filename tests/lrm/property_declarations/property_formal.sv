// 16.12.18: a formal of type property takes a Boolean, a sequence or a property
// expression, as an actual or as the default actual.
module top;
  bit clk;
  logic go, a, b;
  int t;
  bit [0:5] fail_bool, fail_seq, fail_prop, fail_default;

  bit [0:5] gos = 6'b101010;
  bit [0:5] as  = 6'b100010;
  bit [0:5] bs  = 6'b010000;

  property on_go(property q = a |=> b);
    go |-> q;
  endproperty

  a1: assert property (@(posedge clk) on_go(a)) else fail_bool[t] = 1;
  a2: assert property (@(posedge clk) on_go(a ##1 b)) else fail_seq[t] = 1;
  a3: assert property (@(posedge clk) on_go(a |=> b)) else fail_prop[t] = 1;
  a4: assert property (@(posedge clk) on_go) else fail_default[t] = 1;

  initial begin
    for (t = 0; t < 6; t++) begin
      go = gos[t];
      a = as[t];
      b = bs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("Boolean  fail %b", fail_bool);
    $display("sequence fail %b", fail_seq);
    $display("property fail %b", fail_prop);
    $display("default  fail %b", fail_default);
  end
endmodule
