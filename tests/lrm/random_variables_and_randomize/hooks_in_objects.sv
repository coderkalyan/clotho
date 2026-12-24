// 18.6.2: pre_randomize() and post_randomize() are called on the object and on
// all of its random object members, at any depth and in arrays, and not on
// nonrandom ones.
class Leaf;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Child;
  rand Leaf leaf = new;
  int pre, post;
  function void pre_randomize();
    pre++;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Parent;
  rand Child active = new;
  rand Child empty;
  Child plain = new;
  rand Leaf arr [2];
  int pre, post;
  function new();
    foreach (arr[i]) arr[i] = new;
  endfunction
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

  task show(string tag, Child c);
    $display("%s %0d %0d leaf %0d %0d", tag, c.pre, c.post, c.leaf.pre,
             c.leaf.post);
  endtask

  initial begin
    ok = p.randomize();
    $display("ok=%0d", ok);
    $display("parent %0d %0d", p.pre, p.post);
    show("active", p.active);
    show("plain", p.plain);
    foreach (p.arr[i]) $display("arr[%0d] %0d %0d", i, p.arr[i].pre, p.arr[i].post);
  end
endmodule
