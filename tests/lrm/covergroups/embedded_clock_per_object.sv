// Each object's embedded covergroup is sampled on every change of that object's
// m_z.
module top;
  class C;
    bit m_x;
    bit m_z;
    covergroup cov1 @m_z;
      twice: coverpoint m_x { option.at_least = 2; bins b = {1}; }
      thrice: coverpoint m_x { option.at_least = 3; bins b = {1}; }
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
    #1 a.m_z = 1;
    #1 a.m_z = 0;
    #1;
    $display("change a.m_z: a twice=%0.0f thrice=%0.0f zero=%0.0f, b zero=%0.0f",
             a.cov1.twice.get_inst_coverage(), a.cov1.thrice.get_inst_coverage(),
             a.cov1.zero.get_inst_coverage(), b.cov1.zero.get_inst_coverage());
    b.m_z = 1;
    #1;
    $display("change b.m_z: a twice=%0.0f thrice=%0.0f zero=%0.0f, b zero=%0.0f",
             a.cov1.twice.get_inst_coverage(), a.cov1.thrice.get_inst_coverage(),
             a.cov1.zero.get_inst_coverage(), b.cov1.zero.get_inst_coverage());
  end
endmodule
