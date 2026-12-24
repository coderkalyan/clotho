typedef struct {
  string name;
  real value;
} rec_t;

interface class I;
  pure virtual function real scale(real x, string s);
  pure virtual function bit [199:0] rotate(bit [199:0] w);
  pure virtual function rec_t next(rec_t t);
  pure virtual function void edit(ref int q[$], inout string s,
                                  output logic [3:0] n);
endclass

class C implements I;
  virtual function real scale(real x, string s);
    return x * s.len();
  endfunction
  virtual function bit [199:0] rotate(bit [199:0] w);
    return {w[99:0], w[199:100]};
  endfunction
  virtual function rec_t next(rec_t t);
    t.name = {t.name, "x"};
    t.value = t.value * 2.0;
    return t;
  endfunction
  virtual function void edit(ref int q[$], inout string s,
                             output logic [3:0] n);
    q.push_back(3);
    s = {s, "!"};
    n = 4'bx01z;
  endfunction
endclass

module top;
  C c;
  I i;
  real r;
  bit [199:0] wide;
  rec_t t;
  int q[$];
  string s;
  logic [3:0] n;
  initial begin
    c = new;
    i = c;
    r = i.scale(1.5, "abc");
    $display("real %.1f", r);
    wide = {8'ha5, 192'h3c};
    wide = i.rotate(wide);
    $display("wide %h %h", wide[107:100], wide[99:92]);
    t.name = "n";
    t.value = 0.5;
    t = i.next(t);
    $display("struct %s %.1f", t.name, t.value);
    q.push_back(1);
    q.push_back(2);
    s = "hi";
    i.edit(q, s, n);
    $display("args %0d %s %b", q.size(), s, n);
  end
endmodule
