// 7.8.5, 7.9.2: struct indices are compared member by member, so text moved from one
// string to the next makes another index, and an object is compared as a handle.
module top;
  class C;
    int v;
  endclass
  typedef struct {
    string a, b;
  } two_t;
  typedef struct {
    byte a;
    int b;
  } mix_t;
  typedef struct {
    string s;
    C c;
  } obj_t;
  int s[two_t], m[mix_t], o[obj_t];
  two_t k;
  mix_t m1, m2;
  obj_t ok;
  C c1, c2;
  initial begin
    k = '{"ab", "c"};
    s[k] = 1;
    k = '{"a", "bc"};
    $display("strings exists %0d", s.exists(k));
    s[k] = 2;
    s.delete(k);
    k = '{"ab", "c"};
    $display("strings after delete num %0d value %0d", s.num(), s[k]);
    m1 = '{-1, 5};
    m2 = '{1, 5};
    m[m1] = 1;
    m2.a = -1;
    $display("byte and int exists %0d", m.exists(m2));
    c1 = new;
    c2 = new;
    ok = '{"a", c1};
    o[ok] = 1;
    ok.c = c2;
    $display("other object exists %0d", o.exists(ok));
  end
endmodule
