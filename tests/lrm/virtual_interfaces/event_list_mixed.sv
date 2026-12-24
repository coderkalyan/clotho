// One list can hold members of a handle, a class property and a signal.
interface bus;
  logic a = 0, b = 0;
endinterface

class flag;
  logic f = 0;
endclass

module top;
  bus i0();
  bus i1();
  virtual bus v = i1;
  flag o = new;
  logic s = 0;
  string t;

  initial forever @(v.a & v.b or o.f or s) t = {t, $sformatf(" %0d", $time)};

  initial begin
    #1 i1.a = 1;
    #1 i1.b = 1;
    #1 i1.a = 0;
    #1 o.f = 1;
    #1 s = 1;
    #1 i0.a = 1;
    i0.b = 1;
    #1 i1.a = 1;
    #1 $display("events%s", t);
  end
endmodule
