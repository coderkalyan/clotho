// 18.4.1: without constraints every value of the range is equally likely, so in
// 200 calls every bit is seen as 1 and as 0. The exclusive or of two elements
// shows that they are drawn separately.
// A correct simulator fails with probability below 1e-57.
typedef struct packed { bit [3:0] a; bit [3:0] b; } ps_t;

class C;
  rand bit [7:0] u;
  rand byte s;
  rand bit [99:0] w;
  rand logic [7:0] l;
  rand ps_t ps;
  rand bit [7:0] f [2];
endclass

class Spread;
  bit [99:0] ones, zeros;
  function void add(bit [99:0] value);
    ones |= value;
    zeros |= ~value;
  endfunction
  function void show(string name, int width);
    bit [99:0] mask;
    mask = '1;
    mask >>= 100 - width;
    $display("%s: ones=%0d zeros=%0d", name, (ones & mask) == mask,
             (zeros & mask) == mask);
  endfunction
endclass

module top;
  C p = new;
  Spread u = new;
  Spread s = new;
  Spread w = new;
  Spread l = new;
  Spread ps = new;
  Spread f = new;
  int ok;

  initial begin
    repeat (200) begin
      ok += p.randomize();
      u.add(p.u);
      s.add(p.s);
      w.add(p.w);
      l.add(p.l);
      ps.add(p.ps);
      f.add(p.f[0] ^ p.f[1]);
    end
    $display("ok=%0d", ok);
    u.show("bit [7:0]", 8);
    s.show("byte", 8);
    w.show("bit [99:0]", 100);
    l.show("logic [7:0]", 8);
    ps.show("packed structure", 8);
    f.show("fixed array", 8);
  end
endmodule
