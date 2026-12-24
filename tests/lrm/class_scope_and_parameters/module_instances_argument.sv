// 6.22, 8.25: a class declared in a module is a different type in each instance, so it
// gives a package generic a different specialization in each.
package p;
  class Tally #(type T = int);
    static int hits = 0;
    static function int hit();
      hits++;
      return hits;
    endfunction
  endclass
endpackage

module m;
  class Packet;
  endclass
  task run(string who);
    $display("%s %0d", who, p::Tally#(Packet)::hit());
  endtask
endmodule

module n;
  class Packet;
  endclass
  task run(string who);
    $display("%s %0d", who, p::Tally#(Packet)::hit());
  endtask
endmodule

module t;
  m a();
  m b();
  n c();
  initial begin
    a.run("first instance");
    a.run("first instance");
    b.run("second instance");
    c.run("other module");
  end
endmodule
