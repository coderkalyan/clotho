// A variable of type type(this) takes var, and each specialization has its own.
module top;
  class Registry #(type T = int);
    int count = 0;
    static function type(this) get();
      var static type(this) m_inst;
      if (m_inst == null) m_inst = new();
      return m_inst;
    endfunction
  endclass
  Registry #(int) a;
  Registry #(byte) b;
  initial begin
    a = Registry #(int)::get();
    a.count = 5;
    a = null;
    a = Registry #(int)::get();
    b = Registry #(byte)::get();
    $display("count %0d %0d", a.count, b.count);
  end
endmodule
