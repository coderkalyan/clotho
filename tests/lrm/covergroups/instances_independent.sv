// Each new creates an instance with its own coverage; without a coverage
// event an instance is sampled only by its own sample().
module top;
  bit [1:0] x;
  covergroup cg;
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  cg a = new;
  cg b = new();
  initial begin
    x = 1;
    a.sample();
    x = 2;
    b.sample();
    $display("a: 1=%0.0f 2=%0.0f", a.is1.get_inst_coverage(), a.is2.get_inst_coverage());
    $display("b: 1=%0.0f 2=%0.0f", b.is1.get_inst_coverage(), b.is2.get_inst_coverage());
  end
endmodule
