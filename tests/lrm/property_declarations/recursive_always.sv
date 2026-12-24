// 16.12.17: prop_always requires p at every tick from the one after go, however
// many, and an attempt fails once.
module top;
  bit clk;
  logic go, ok;
  int t;

  property prop_always(p);
    p and (1'b1 |=> prop_always(p));
  endproperty

  property always_after(s, p);
    s |=> prop_always(p);
  endproperty

  a1: assert property (@(posedge clk) always_after(go, ok))
    else $display("failed at tick %0d", t);

  initial begin
    for (t = 0; t < 300; t++) begin
      go = t == 2;
      ok = !(t inside {1, 2, 270, 280});
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("done");
  end
endmodule
