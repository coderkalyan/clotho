// Table 19-3, 19.3: with strobe the sample is taken in the Postponed region, after the
// nonblocking update and after the assertion's pass statement in the Reactive region
// (16.14.1); without it, at the instant of the clocking event.
module t;
  bit clk;
  int x;
  covergroup cs @(posedge clk);
    type_option.strobe = 1;
    at_event: coverpoint x { bins b = {1}; }
    after_event: coverpoint x { bins b = {2}; }
    after_nba: coverpoint x { bins b = {3}; }
    after_reactive: coverpoint x { bins b = {4}; }
  endgroup
  covergroup ci @(posedge clk);
    at_event: coverpoint x { bins b = {1}; }
    after_event: coverpoint x { bins b = {2}; }
    after_nba: coverpoint x { bins b = {3}; }
    after_reactive: coverpoint x { bins b = {4}; }
  endgroup
  cs s;
  ci i;
  assert property (@(posedge clk) 1'b1) x = 4;
  initial begin
    s = new;
    i = new;
    #1;
    x = 1;
    clk = 1;
    x = 2;
    x <= 3;
    #1;
    $display("strobe: %0.2f %0.2f %0.2f %0.2f", s.at_event.get_inst_coverage(),
             s.after_event.get_inst_coverage(), s.after_nba.get_inst_coverage(),
             s.after_reactive.get_inst_coverage());
    $display("no strobe: %0.2f %0.2f %0.2f %0.2f", i.at_event.get_inst_coverage(),
             i.after_event.get_inst_coverage(), i.after_nba.get_inst_coverage(),
             i.after_reactive.get_inst_coverage());
  end
endmodule
