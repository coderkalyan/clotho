// 18.11, 18.6.2: a rand handle that is not an argument is state for the call:
// its object is neither randomized nor given the hooks. A handle that is an
// argument is random although it is not declared rand.
class Child;
  rand bit [7:0] v;
  int pre, post;
  constraint k { v == 9; }
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Parent;
  rand bit [7:0] x;
  rand Child a = new;
  Child b = new;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

module top;
  Parent p = new;
  int ok;

  task show(string tag);
    $display("%s ok=%0d", tag, ok);
    $display("  parent pre=%0d post=%0d", p.pre, p.post);
    $display("  a.v=%0d pre=%0d post=%0d", p.a.v, p.a.pre, p.a.post);
    $display("  b.v=%0d pre=%0d post=%0d", p.b.v, p.b.pre, p.b.post);
  endtask

  initial begin
    ok = p.randomize(x);
    show("(x)");
    ok = p.randomize(b);
    show("(b)");
  end
endmodule
