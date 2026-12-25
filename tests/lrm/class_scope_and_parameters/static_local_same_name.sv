// 6.21, 8.25: a static variable in a method belongs to that method of that
// specialization, whatever else is called the same.
package p;
  class Factory #(type T = int);
    static function int make();
      static int n = 100;
      n++;
      return n;
    endfunction
  endclass

  class Maker #(type T = int);
    static function int make();
      static int n = 200;
      n++;
      return n;
    endfunction
  endclass

  function int make();
    static int n = 300;
    n++;
    return n;
  endfunction

  class H;
    static function int make();
      static int n = 400;
      n++;
      return n;
    endfunction
  endclass

  class Typed #(type T = int);
    static function T next();
      static T last = 127;
      last++;
      return last;
    endfunction
  endclass
endpackage

module t;
  class Packet;
  endclass

  function int make();
    static int n = 500;
    n++;
    return n;
  endfunction

  class L;
    static function int make();
      static int n = 600;
      n++;
      return n;
    endfunction
  endclass

  initial begin
    $display("Factory#(int) %0d", p::Factory#(int)::make());
    $display("Factory#(bit) %0d", p::Factory#(bit)::make());
    $display("Factory#(Packet) %0d", p::Factory#(Packet)::make());
    $display("Maker#(Packet) %0d", p::Maker#(Packet)::make());
    $display("package function %0d", p::make());
    $display("package class %0d", p::H::make());
    $display("module function %0d", make());
    $display("module class %0d", L::make());
    $display("Factory#(int) %0d", p::Factory#(int)::make());
    $display("Factory#(Packet) %0d", p::Factory#(Packet)::make());
    $display("Maker#(Packet) %0d", p::Maker#(Packet)::make());
    $display("type int %0d", p::Typed#(int)::next());
    $display("type byte %0d", p::Typed#(byte)::next());
  end
endmodule
