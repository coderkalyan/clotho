// The clocking event can be a property of an object that the constructor
// creates before the covergroup.
module top;
  class Helper;
    int m_ev;
  endclass
  class MyClass;
    Helper m_obj;
    int m_a;
    covergroup Cov @(m_obj.m_ev);
      is5: coverpoint m_a { bins b = {5}; }
    endgroup
    function new();
      m_obj = new;
      Cov = new;
    endfunction
  endclass
  MyClass o;
  initial begin
    o = new;
    o.m_a = 5;
    #1 $display("before: %0.0f", o.Cov.is5.get_inst_coverage());
    o.m_obj.m_ev = 1;
    #1 $display("after: %0.0f", o.Cov.is5.get_inst_coverage());
  end
endmodule
