// 19.3: with strobe, several clocking events in a time slot make one sample of each
// instance; without it, one each. The bin needs two hits.
module t;
  bit clk, x;
  covergroup cs @(posedge clk);
    type_option.strobe = 1;
    a: coverpoint x { option.at_least = 2; bins z = {0}; }
  endgroup
  covergroup ci @(posedge clk);
    a: coverpoint x { option.at_least = 2; bins z = {0}; }
  endgroup
  cs s1, s2;
  ci i;
  initial begin
    s1 = new;
    s2 = new;
    i = new;
    #1 clk = 1;
    #0 clk = 0;
    #0 clk = 1;
    #1;
    $display("two events in one slot: strobe %0.2f", s1.a.get_inst_coverage());
    $display("two events in one slot: strobe, second instance %0.2f",
             s2.a.get_inst_coverage());
    $display("two events in one slot: no strobe %0.2f", i.a.get_inst_coverage());
    clk = 0;
    #1 clk = 1;
    #1;
    $display("one more slot: strobe %0.2f", s1.a.get_inst_coverage());
    $display("one more slot: strobe, second instance %0.2f", s2.a.get_inst_coverage());
  end
endmodule
