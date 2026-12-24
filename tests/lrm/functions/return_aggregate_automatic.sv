// 13.4.1, 10.8, 10.9: an automatic function may return an aggregate given as an
// assignment pattern, as a call, as a removed queue element or as a variable,
// though its own variables end with the call.
module top;
  typedef struct { int a; int b; } pair_t;
  typedef struct { int a; string s; } mixed_t;
  typedef int triple_t [0:2];
  typedef string names_t [0:1];

  triple_t t;
  pair_t p, p2;
  mixed_t m;
  names_t n;

  function automatic triple_t triple_pattern(int v);
    return '{v, v + 1, v + 2};
  endfunction

  function automatic triple_t triple_call(int v);
    return triple_pattern(v);
  endfunction

  function automatic triple_t triple_pop();
    triple_t q[$];
    q.push_back('{1, 2, 3});
    return q.pop_back();
  endfunction

  function automatic pair_t pair_pattern(int v);
    return '{b: v + 1, a: v};
  endfunction

  function automatic pair_t pair_call(int v);
    return pair_pattern(v);
  endfunction

  function automatic pair_t pair_pop();
    pair_t q[$];
    q.push_back('{5, 6});
    return q.pop_back();
  endfunction

  function automatic mixed_t mixed_pattern();
    return '{7, "hello"};
  endfunction

  function automatic mixed_t mixed_call();
    return mixed_pattern();
  endfunction

  function automatic mixed_t mixed_pop();
    mixed_t q[$];
    q.push_back('{9, "world"});
    return q.pop_back();
  endfunction

  function automatic names_t names_variable();
    names_t l;
    l[0] = "hi";
    l[1] = "there";
    return l;
  endfunction

  function automatic pair_t pair_variable();
    pair_t l;
    l.a = l.a + 1;
    l.b = l.b + 2;
    return l;
  endfunction

  initial begin
    t = triple_pattern(4);
    $display("array pattern %0d %0d %0d", t[0], t[1], t[2]);
    t = triple_call(7);
    $display("array call %0d %0d %0d", t[0], t[1], t[2]);
    t = triple_pop();
    $display("array pop %0d %0d %0d", t[0], t[1], t[2]);

    p = pair_pattern(3);
    $display("struct pattern %0d %0d", p.a, p.b);
    p = pair_call(1);
    $display("struct call %0d %0d", p.a, p.b);
    p = pair_pop();
    $display("struct pop %0d %0d", p.a, p.b);

    m = mixed_pattern();
    $display("struct with string pattern %0d %s", m.a, m.s);
    m = '{0, ""};
    m = mixed_call();
    $display("struct with string call %0d %s", m.a, m.s);
    m = mixed_pop();
    $display("struct with string pop %0d %s", m.a, m.s);

    n = names_variable();
    $display("string array variable %s %s", n[0], n[1]);

    p = pair_variable();
    p2 = pair_variable();
    $display("struct variable first %0d %0d", p.a, p.b);
    $display("struct variable second %0d %0d", p2.a, p2.b);
  end
endmodule
