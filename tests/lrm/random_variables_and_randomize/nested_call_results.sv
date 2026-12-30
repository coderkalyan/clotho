// 18.6.1, 18.6.3: a call and one that its hook makes each have their own result.
// A failure keeps the values and skips post_randomize() of the failed call only.
class C;
  rand bit [3:0] x;
  bit [3:0] lim;
  C inner;
  bit in_post;
  int nested, post;
  constraint k { x > lim; }
  function void pre_randomize();
    if (inner != null && !in_post) nested = inner.randomize();
  endfunction
  function void post_randomize();
    post++;
    if (inner != null && in_post) nested = inner.randomize();
  endfunction
endclass

module top;
  C o = new, i = new;
  int ok;

  function void show(string what);
    $display("%s: ok=%0d nested=%0d x=%0d %0d post=%0d %0d", what, ok, o.nested,
             o.x, i.x, o.post, i.post);
  endfunction

  initial begin
    o.inner = i;
    o.lim = 14; i.lim = 15;
    o.x = 7; i.x = 9; o.nested = -1;
    ok = o.randomize();
    show("nested fails in pre");
    o.in_post = 1;
    o.x = 7; o.nested = -1;
    ok = o.randomize();
    show("nested fails in post");
    o.in_post = 0;
    o.lim = 15; i.lim = 14;
    o.x = 7; o.nested = -1;
    ok = o.randomize();
    show("outer fails");
  end
endmodule
