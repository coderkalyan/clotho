// The sample is taken the instant the clocking event occurs, as if the
// process that caused it had called sample(): before x becomes 2, whatever
// causes the event.
module top;
  bit [1:0] x;
  bit vclk, rclk, nclk;
  event e;
  covergroup by_variable @(posedge vclk);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  covergroup by_ref (ref bit clk) @(posedge clk);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  covergroup by_event (event ev) @(ev);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  covergroup by_nba @(posedge nclk);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  class C;
    bit clk;
    bit [1:0] y;
    covergroup cg @(posedge clk);
      is1: coverpoint y { bins b = {1}; }
      is2: coverpoint y { bins b = {2}; }
    endgroup
    function new();
      cg = new;
    endfunction
    function void go();
      y = 1;
      clk = 1;
      y = 2;
    endfunction
  endclass
  by_variable cv = new;
  by_ref cr = new(rclk);
  by_event ce = new(e);
  by_nba cn = new;
  C o;
  initial begin
    o = new;
    #1;
    x = 1;
    vclk = 1;
    x = 2;
    #1;
    x = 1;
    rclk = 1;
    x = 2;
    #1;
    x = 1;
    -> e;
    x = 2;
    #1;
    x = 1;
    #1;
    nclk <= 1;
    x <= 2;
    #1;
    o.go();
    #1;
    $display("variable:    1=%0.0f 2=%0.0f", cv.is1.get_inst_coverage(), cv.is2.get_inst_coverage());
    $display("ref:         1=%0.0f 2=%0.0f", cr.is1.get_inst_coverage(), cr.is2.get_inst_coverage());
    $display("event:       1=%0.0f 2=%0.0f", ce.is1.get_inst_coverage(), ce.is2.get_inst_coverage());
    $display("nonblocking: 1=%0.0f 2=%0.0f", cn.is1.get_inst_coverage(), cn.is2.get_inst_coverage());
    $display("method:      1=%0.0f 2=%0.0f", o.cg.is1.get_inst_coverage(), o.cg.is2.get_inst_coverage());
  end
endmodule
