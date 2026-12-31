// A static property holds an object whose class uses a handle, so its class is in use before
// any module is; the top-level modules without an instance change nothing (25.9).
interface bus;
  bit is_async = 0;
endinterface

package p;
  class component;
    virtual function void build();
    endfunction
  endclass

  class agent extends component;
    static virtual bus db;
    virtual bus v;
    virtual function void build();
      v = db;
      v.is_async = 1;
      $display("built %0d", v.is_async);
    endfunction
  endclass

  class registry;
    static agent proto = new;
  endclass
endpackage

module a_top;
endmodule

module m_top;
  bus b();
  p::component c;
  initial begin
    p::agent::db = b;
    c = p::registry::proto;
    c.build();
    $display("instance %0d", b.is_async);
  end
endmodule
