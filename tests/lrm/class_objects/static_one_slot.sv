// 8.9: a static property is one variable, whether a method, a handle or the
// class name reaches it, and from any module. Each line shows it read by a
// method, through a handle and through the class name.
class Unit;
  static int n;
  static string s;
  static int q[$];
  static function void set(int v);
    n = v;
    s = $sformatf("s%0d", v);
    q.push_back(v);
  endfunction
  static function string show();
    return $sformatf("%0d %s %0d", n, s, q.size());
  endfunction
endclass

package p;
  class Pack;
    static int n;
    static string s;
    static int q[$];
    static function void set(int v);
      n = v;
      s = $sformatf("s%0d", v);
      q.push_back(v);
    endfunction
    static function string show();
      return $sformatf("%0d %s %0d", n, s, q.size());
    endfunction
  endclass
endpackage

module other;
  initial begin
    repeat (3) begin
      #1;
      $display("other module: unit [%0d %s %0d], package [%0d %s %0d]",
               Unit::n, Unit::s, Unit::q.size(),
               p::Pack::n, p::Pack::s, p::Pack::q.size());
      #1;
    end
  end
endmodule

module top;
  Unit u = new;
  p::Pack k = new;

  function automatic void read(string how);
    $display("%s: unit [%s] [%0d %s %0d] [%0d %s %0d]", how, Unit::show(),
             u.n, u.s, u.q.size(), Unit::n, Unit::s, Unit::q.size());
    $display("%s: package [%s] [%0d %s %0d] [%0d %s %0d]", how, p::Pack::show(),
             k.n, k.s, k.q.size(), p::Pack::n, p::Pack::s, p::Pack::q.size());
  endfunction

  initial begin
    Unit::set(1);
    p::Pack::set(1);
    read("method");
    #2;
    u.n = 2;
    u.s = "s2";
    u.q.push_back(2);
    k.n = 2;
    k.s = "s2";
    k.q.push_back(2);
    read("handle");
    #2;
    Unit::n = 3;
    Unit::s = "s3";
    Unit::q.push_back(3);
    p::Pack::n = 3;
    p::Pack::s = "s3";
    p::Pack::q.push_back(3);
    read("class");
  end
endmodule
