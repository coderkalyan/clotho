// 18.6.2, 18.5.8: pre_randomize() runs before the object is randomized, so an
// object it puts into a rand handle takes part in the same call, at any depth,
// and the object that was there before does not. A correct simulator fails with
// probability 2 * 2**-640.
class Leaf;
  rand int v;
  int post;
  function void post_randomize();
    post++;
  endfunction
endclass

class Mid;
  rand Leaf leaf;
  rand int v;
  int post;
  function void pre_randomize();
    leaf = new;
  endfunction
  function void post_randomize();
    post++;
  endfunction
endclass

class Outer;
  rand Mid mid;
  function void pre_randomize();
    mid = new;
  endfunction
endclass

module top;
  Outer p = new;
  Mid first_mid = new;
  Leaf first_leaf = new;
  int ok, mid_post, leaf_post;
  bit mid_random, leaf_random;

  initial begin
    first_mid.leaf = first_leaf;
    p.mid = first_mid;
    repeat (20) begin
      ok += p.randomize();
      if (p.mid.v != 0) mid_random = 1;
      if (p.mid.leaf.v != 0) leaf_random = 1;
      mid_post += p.mid.post;
      leaf_post += p.mid.leaf.post;
    end
    $display("ok=%0d", ok);
    $display("created mid: randomized=%0d post=%0d", mid_random, mid_post);
    $display("created leaf: randomized=%0d post=%0d", leaf_random, leaf_post);
    $display("replaced mid: v=%0d post=%0d", first_mid.v, first_mid.post);
    $display("replaced leaf: v=%0d post=%0d", first_leaf.v, first_leaf.post);
  end
endmodule
