// strobe has no effect on calls of sample(): each samples at once.
module top;
  bit clk;
  bit [1:0] x;
  covergroup cg @(posedge clk);
    type_option.strobe = 1;
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
    is3: coverpoint x { bins b = {3}; }
  endgroup
  cg c = new;
  initial begin
    #1;
    x = 1;
    c.sample();
    x = 2;
    c.sample();
    x = 3;
    #1;
    $display("1=%0.0f 2=%0.0f 3=%0.0f", c.is1.get_inst_coverage(), c.is2.get_inst_coverage(),
             c.is3.get_inst_coverage());
  end
endmodule
