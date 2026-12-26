// 18.6.2: every pre_randomize() runs before any object gets a new value, and
// every post_randomize() runs after all of them have theirs. Each hook records
// the variables of all three objects, declared before and after the handles. A
// correct simulator fails with probability below 2**-157.
module top;
  typedef bit [4:0][31:0] values_t;

  typedef class Outer;

  class Leaf;
    rand int v;
    Outer root;
    values_t at_pre, at_post;
    function void pre_randomize();
      at_pre = root.values();
    endfunction
    function void post_randomize();
      at_post = root.values();
    endfunction
  endclass

  class Mid;
    rand int first;
    rand Leaf leaf = new;
    rand int last;
    Outer root;
    values_t at_pre, at_post;
    function void pre_randomize();
      at_pre = root.values();
    endfunction
    function void post_randomize();
      at_post = root.values();
    endfunction
  endclass

  class Outer;
    rand int first;
    rand Mid mid = new;
    rand int last;
    values_t at_pre, at_post;
    function values_t values();
      return {first, last, mid.first, mid.last, mid.leaf.v};
    endfunction
    function void pre_randomize();
      at_pre = values();
    endfunction
    function void post_randomize();
      at_post = values();
    endfunction
  endclass

  Outer p = new;
  values_t old_values, new_values;
  int ok, changed;
  int pre_outer, pre_mid, pre_leaf, post_outer, post_mid, post_leaf;

  initial begin
    p.mid.root = p;
    p.mid.leaf.root = p;
    repeat (4) begin
      old_values = p.values();
      ok += p.randomize();
      new_values = p.values();
      if (new_values != old_values) changed++;
      if (p.at_pre == old_values) pre_outer++;
      if (p.mid.at_pre == old_values) pre_mid++;
      if (p.mid.leaf.at_pre == old_values) pre_leaf++;
      if (p.at_post == new_values) post_outer++;
      if (p.mid.at_post == new_values) post_mid++;
      if (p.mid.leaf.at_post == new_values) post_leaf++;
    end
    $display("ok=%0d changed=%0d", ok, changed);
    $display("pre saw the old values: outer=%0d mid=%0d leaf=%0d", pre_outer,
             pre_mid, pre_leaf);
    $display("post saw the new values: outer=%0d mid=%0d leaf=%0d", post_outer,
             post_mid, post_leaf);
  end
endmodule
