// Each object has its own instance of the embedded covergroup, which covers the
// properties of that object.
module top;
  class C;
    bit m_x;
    covergroup cov1;
      one: coverpoint m_x { bins b = {1}; }
      zero: coverpoint m_x { bins b = {0}; }
    endgroup
    function new();
      cov1 = new;
    endfunction
  endclass
  C a, b;
  initial begin
    a = new;
    b = new;
    a.m_x = 1;
    a.cov1.sample();
    $display("sample a: a one=%0.0f zero=%0.0f, b one=%0.0f zero=%0.0f",
             a.cov1.one.get_inst_coverage(), a.cov1.zero.get_inst_coverage(),
             b.cov1.one.get_inst_coverage(), b.cov1.zero.get_inst_coverage());
    b.cov1.sample();
    $display("sample b: a one=%0.0f zero=%0.0f, b one=%0.0f zero=%0.0f",
             a.cov1.one.get_inst_coverage(), a.cov1.zero.get_inst_coverage(),
             b.cov1.one.get_inst_coverage(), b.cov1.zero.get_inst_coverage());
  end
endmodule
