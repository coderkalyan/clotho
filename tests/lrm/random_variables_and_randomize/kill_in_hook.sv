// 9.7, 18.6.2: a hook of a nested call kills the process. Neither call goes on,
// and later calls in another process are not affected, also on the same objects.
class Inner;
  rand bit [3:0] x;
  bit stop;
  constraint k { x == 5; }
  function void pre_randomize();
    process me;
    if (stop) begin
      me = process::self();
      me.kill();
      $display("hook went on");
    end
  endfunction
endclass

class Outer;
  rand bit [3:0] y;
  Inner inner = new;
  int nested, post;
  constraint k { y == 6; }
  function void pre_randomize();
    nested = inner.randomize();
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

module top;
  Outer o = new;
  process p;
  process::state s;
  int ok;

  initial begin
    p = process::self();
    o.inner.stop = 1;
    ok = o.randomize();
    $display("caller went on");
  end

  initial begin
    #1 s = p.status();
    $display("%s y=%0d x=%0d post=%0d", s.name(), o.y, o.inner.x, o.post);
    o.inner.stop = 0;
    ok = o.randomize();
    $display("ok=%0d nested=%0d y=%0d x=%0d post=%0d", ok, o.nested, o.y,
             o.inner.x, o.post);
  end
endmodule
