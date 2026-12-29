// A dotted name whose select the object's member cannot take does not resolve in the object,
// so it is the caller's, whatever the member is (18.7).
module t;
  class Cfg;
    int max;
  endclass

  class Handle;
    rand int x;
    Cfg cfg;
  endclass

  class Function;
    rand int x;
    function int cfg();
      return 1;
    endfunction
  endclass

  class Block;
    rand int x;
    constraint cfg { x < 1000; }
  endclass

  // The object's own element is what the name reaches, where its member can be indexed.
  class Array;
    rand int x;
    Cfg cfg[2];
    function new;
      cfg[1] = new;
      cfg[1].max = 5;
    endfunction
  endclass

  Cfg cfg[2];
  int ret;

  generated g();
  keyed k();

  initial begin
    Handle h;
    Function f;
    Block b;
    Array a;
    cfg[1] = new;
    cfg[1].max = 17;
    h = new;
    ret = h.randomize() with { x == cfg[1].max; };
    $display("handle: %0d %0d", ret, h.x);
    f = new;
    ret = f.randomize() with { x == cfg[1].max; };
    $display("function: %0d %0d", ret, f.x);
    b = new;
    ret = b.randomize() with { x == cfg[1].max; };
    $display("constraint block: %0d %0d", ret, b.x);
    a = new;
    ret = a.randomize() with { x == cfg[1].max; };
    $display("own array: %0d %0d", ret, a.x);
  end
endmodule

// The caller's name is a generate block.
module generated;
  class C;
    rand int x;
    int cfg;
    int gen;
  endclass
  for (genvar i = 0; i < 2; i++) begin : gen
    int max = 30 + i;
  end

  initial begin
    static C c = new;
    int ret;
    #1;
    ret = c.randomize() with { x == gen[1].max; };
    $display("generate block: %0d %0d", ret, c.x);
  end
endmodule

// The object's cfg has no member max whatever its index is, so an index that only the
// caller's cfg takes is no error.
module keyed;
  class Cfg;
    int max;
  endclass
  class C;
    rand int x;
    int cfg;
  endclass

  Cfg cfg[string];
  Cfg queue[$];

  class Q;
    rand int x;
    int queue;
  endclass

  initial begin
    static C c = new;
    static Q q = new;
    static string key = "a";
    int ret;
    #2;
    cfg[key] = new;
    cfg[key].max = 44;
    ret = c.randomize() with { x == cfg[key].max; };
    $display("string key: %0d %0d", ret, c.x);
    queue.push_back(cfg[key]);
    ret = q.randomize() with { x == queue[$].max; };
    $display("last of a queue: %0d %0d", ret, q.x);
  end
endmodule
