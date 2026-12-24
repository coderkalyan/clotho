// 8.25: matching specializations of a class in a package are one type everywhere: in
// every module and in every instance of one module.
package p;
  class C #(int N = 1);
    static int n = 0;
    static function int hit();
      n++;
      return n;
    endfunction
  endclass
endpackage

module m1;
  task run(string who);
    $display("%s %0d", who, p::C#(4)::hit());
  endtask
endmodule

module m2;
  import p::*;
  task run(string who);
    $display("%s %0d", who, C#(4)::hit());
  endtask
endmodule

module t;
  m1 a();
  m1 b();
  m2 c();
  initial begin
    a.run("first instance");
    b.run("second instance");
    c.run("other module");
    $display("top %0d, other value %0d", p::C#(4)::n, p::C#(5)::n);
  end
endmodule
