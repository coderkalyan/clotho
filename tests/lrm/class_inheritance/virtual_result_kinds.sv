// 8.20, 8.21, 8.22: a virtual function may return any type. The results of all objects
// are fetched before any is printed, so that none may share storage with another.
module t;
  typedef struct {
    string s;
    int i;
  } rec_t;
  typedef int list_t [$];
  typedef logic [199:0] wide_t;

  virtual class Src;
    pure virtual function rec_t rec();
    pure virtual function list_t list();
    pure virtual function string name();
    pure virtual function real level();
    pure virtual function wide_t wide();
    function int total();
      list_t q;
      int sum = 0;
      q = list();
      for (int i = 0; i < q.size(); i++)
        sum += q[i];
      return sum;
    endfunction
    function string shout();
      return {name(), "!"};
    endfunction
  endclass

  class One extends Src;
    virtual function rec_t rec();
      rec_t r;
      r.s = "one";
      r.i = 1;
      return r;
    endfunction
    virtual function list_t list();
      list_t q;
      q.push_back(1);
      q.push_back(2);
      return q;
    endfunction
    virtual function string name();
      return "one";
    endfunction
    virtual function real level();
      return 1.5;
    endfunction
    virtual function wide_t wide();
      return {4'ha, 92'h0, 8'h3c, 92'h0, 4'h5};
    endfunction
  endclass

  class Two extends One;
    virtual function rec_t rec();
      rec_t r;
      r.s = "two";
      r.i = 2;
      return r;
    endfunction
    virtual function list_t list();
      list_t q;
      q.push_back(7);
      q.push_back(8);
      q.push_back(9);
      return q;
    endfunction
    virtual function string name();
      return "two";
    endfunction
    virtual function real level();
      return 2.5;
    endfunction
    virtual function wide_t wide();
      return {4'hx, 92'h0, 8'hc3, 92'h0, 4'h6};
    endfunction
  endclass

  initial begin
    One one;
    Two two;
    Src a;
    Src b;
    One c;
    rec_t ra, rb, rc;
    list_t qa, qb, qc;
    string sa, sb, sc;
    real la, lb, lc;
    wide_t wa, wb, wc;
    int ta, tb, tc;
    string ha, hb, hc;

    one = new;
    two = new;
    a = one;
    b = two;
    c = two;
    ra = a.rec();   rb = b.rec();   rc = c.rec();
    qa = a.list();  qb = b.list();  qc = c.list();
    sa = a.name();  sb = b.name();  sc = c.name();
    la = a.level(); lb = b.level(); lc = c.level();
    wa = a.wide();  wb = b.wide();  wc = c.wide();
    ta = a.total(); tb = b.total(); tc = c.total();
    ha = a.shout(); hb = b.shout(); hc = c.shout();

    $display("struct: %s %0d, %s %0d, %s %0d", ra.s, ra.i, rb.s, rb.i, rc.s, rc.i);
    $display("queue sizes: %0d, %0d, %0d", qa.size(), qb.size(), qc.size());
    $display("queue ends: %0d %0d, %0d %0d, %0d %0d", qa[0], qa[1], qb[0], qb[2], qc[0], qc[2]);
    $display("string: %s, %s, %s", sa, sb, sc);
    $display("real: %.1f, %.1f, %.1f", la, lb, lc);
    $display("vector one: %h %h %h", wa[199:196], wa[103:96], wa[3:0]);
    $display("vector two: %h %h %h", wb[199:196], wb[103:96], wb[3:0]);
    $display("vector two through One: %h %h %h", wc[199:196], wc[103:96], wc[3:0]);
    $display("queue used in base: %0d, %0d, %0d", ta, tb, tc);
    $display("string used in base: %s, %s, %s", ha, hb, hc);
  end
endmodule
