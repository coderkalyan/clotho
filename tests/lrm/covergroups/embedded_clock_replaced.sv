// The clocking event is a change of the expression m_obj.m_ev (9.4.2): after
// m_obj is assigned another object, that object's m_ev causes it.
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
  Helper old, repl;
  initial begin
    o = new;
    o.m_a = 5;
    old = o.m_obj;
    repl = new;
    #1 o.m_obj = repl;
    #1 $display("replaced: %0.0f", o.Cov.is5.get_inst_coverage());
    old.m_ev = 1;
    #1 $display("old changed: %0.0f", o.Cov.is5.get_inst_coverage());
    repl.m_ev = 1;
    #1 $display("new changed: %0.0f", o.Cov.is5.get_inst_coverage());
  end
endmodule
