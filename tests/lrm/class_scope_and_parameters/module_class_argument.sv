// 8.25, 8.9: a package generic specialized with types a module declares works on the
// module's own class: its statics, its constructor and the variables its methods use.
package p;
  class Base;
    static int total = 0;
    function new();
      total++;
    endfunction
  endclass

  class Factory #(type T);
    static int made = 10;
    static function T create();
      T h;
      h = new;
      made++;
      return h;
    endfunction
    static function void bump(T h);
      h.count += 100;
      T::count += 1000;
    endfunction
    static function int peek();
      return T::count;
    endfunction
    static function void run(T h);
      h.run();
    endfunction
  endclass

  class Pair #(type A = int, type B = int);
    static int hits = 0;
    static function int hit();
      hits++;
      return hits;
    endfunction
  endclass
endpackage

module t;
  int hits = 0;
  typedef enum {RED, GREEN} color_t;

  class Packet extends p::Base;
    static int count = 0;
    int id;
    function new();
      static int n = 0;
      n++;
      id = n;
      count++;
    endfunction
    function void run();
      hits++;
    endfunction
  endclass

  Packet a, b, c;

  initial begin
    a = p::Factory#(Packet)::create();
    b = new;
    c = p::Factory#(Packet)::create();
    $display("ids %0d %0d %0d", a.id, b.id, c.id);
    $display("count %0d", Packet::count);
    $display("base total %0d", p::Base::total);
    $display("made %0d", p::Factory#(Packet)::made);

    p::Factory#(Packet)::bump(a);
    $display("bumped, by scope %0d", Packet::count);
    $display("bumped, by handle %0d", b.count);
    Packet::count = 5;
    $display("peek %0d", p::Factory#(Packet)::peek());

    p::Factory#(Packet)::run(a);
    a.run();
    $display("module variable %0d", hits);

    $display("pair with class %0d", p::Pair#(p::Base, Packet)::hit());
    $display("pair with class %0d", p::Pair#(p::Base, Packet)::hit());
    $display("pair with int %0d", p::Pair#(p::Base, int)::hit());
    $display("pair with enum %0d", p::Pair#(p::Base, color_t)::hit());
  end
endmodule
