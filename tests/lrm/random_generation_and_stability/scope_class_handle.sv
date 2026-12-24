// 18.12, 18.4: a class handle as an argument is a random handle: the object's
// random variables are solved with its constraints and its hooks run, and the
// handle itself does not change. A null handle adds nothing.
module top;
  class C;
    rand int x;
    int      kept = 5;
    int      pre, post;
    constraint range { x inside {[1:9]}; }

    function void pre_randomize();
      pre++;
    endfunction

    function void post_randomize();
      post++;
    endfunction
  endclass

  C   o, same, none;
  int ok;

  initial begin
    o = new;
    same = o;
    ok = std::randomize(o);
    $display("contents: ok=%0d constraint holds=%b", ok, o.x >= 1 && o.x <= 9);
    $display("property without rand: %0d", o.kept);
    $display("hooks: pre=%0d post=%0d", o.pre, o.post);
    $display("same object: %b", o == same);
    ok = std::randomize(o) with { o.x == 4; };
    $display("constraint on a member: ok=%0d x=%0d", ok, o.x);
    ok = std::randomize(none);
    $display("null handle: ok=%0d still null=%b", ok, none == null);
  end
endmodule
