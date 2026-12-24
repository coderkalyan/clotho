// 13.4.2, 6.21, 6.8: the implicit variable and the output formals of an automatic
// function or class method start each call at their default value, member by member
// and element by element.
typedef struct { int a; real r; } pair_t;
typedef int triple_t [3];

class K;
  function pair_t m_st(int x);
    m_st.a = m_st.a + x;
    m_st.r = m_st.r + 1.5;
  endfunction

  function triple_t m_ar(int x);
    m_ar[1] = m_ar[1] + x;
  endfunction

  static function pair_t sm_st(int x);
    sm_st.a = sm_st.a + x;
    sm_st.r = sm_st.r + 1.5;
  endfunction
endclass

module top;
  pair_t s;
  triple_t t;
  K k;

  function automatic pair_t f_st(int x);
    f_st.a = f_st.a + x;
    f_st.r = f_st.r + 1.5;
  endfunction

  function automatic triple_t f_ar(int x);
    f_ar[1] = f_ar[1] + x;
  endfunction

  function automatic void f_out(output pair_t o, output triple_t a, input int x);
    o.a = o.a + x;
    o.r = o.r + 1.5;
    a[2] = a[2] + x;
  endfunction

  initial begin
    k = new();
    for (int x = 3; x <= 4; x++) begin
      s = f_st(x);
      $display("function struct %0d %.1f", s.a, s.r);
      t = f_ar(x);
      $display("function array %0d %0d %0d", t[0], t[1], t[2]);
      f_out(s, t, x);
      $display("output struct %0d %.1f", s.a, s.r);
      $display("output array %0d %0d %0d", t[0], t[1], t[2]);
      s = k.m_st(x);
      $display("method struct %0d %.1f", s.a, s.r);
      t = k.m_ar(x);
      $display("method array %0d %0d %0d", t[0], t[1], t[2]);
      s = K::sm_st(x);
      $display("static method struct %0d %.1f", s.a, s.r);
    end
  end
endmodule
