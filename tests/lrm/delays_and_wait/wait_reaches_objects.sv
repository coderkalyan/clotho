// 9.4.2: every change to an object member or array element that a method in the
// condition references causes a new evaluation, also when a second method or an
// associative array of objects lies in between. The write to stranger at 1 releases
// nothing, and the first write to the array, at 3, leaves its condition false.
`timescale 1ns/1ns
module top;
  typedef struct { string name; } tag_t;
  typedef struct { int id; tag_t tag; } labelled_t;

  class Leaf;
    int n;
    function bit full();
      return n == 2;
    endfunction
  endclass
  class Owner;
    Leaf leaf = new;
    function bit done();
      return leaf.full();
    endfunction
  endclass
  class Sums;
    int v [3];
    function int total();
      int sum = 0;
      foreach (v[i]) sum += v[i];
      return sum;
    endfunction
  endclass
  class Named;
    labelled_t labelled;
    function bit is_go();
      return labelled.tag.name == "go";
    endfunction
  endclass
  class Key;
  endclass

  Owner owner = new;
  Leaf stranger = new;
  Sums sums = new;
  Named named = new;
  Key key = new;
  Leaf by_key [Key];
  int index = 1;

  initial begin
    by_key[key] = new;
    fork
      wait (owner.done()) $display("nested method %0d", $time);
      wait (sums.total() == 6) $display("array in method %0d", $time);
      wait (by_key[key].n == 1) $display("object by key %0d", $time);
      wait (named.is_go()) $display("string in method %0d", $time);
    join_none
    #1 stranger.n = 2;
    #1 owner.leaf.n = 2;
    #1 sums.v[0] = 1;
    #1 sums.v[index] = 5;
    #1 by_key[key].n = 1;
    #1 named.labelled.tag.name = "go";
  end
endmodule
