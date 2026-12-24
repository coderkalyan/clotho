// 9.4.2, 9.4.3: a condition on a property of any kind is evaluated again when that
// property of that object changes. Kind k is written at 2k - 1 in the first object,
// through its handle, and at 2k in the second, by a method of the class. Number 5 is
// not used, so nothing is written at 9 and 10.
`timescale 1ns/1ns
module top;
  class Node;
  endclass
  typedef struct { int a, b; } pair_t;
  typedef struct { string name; } tag_t;
  typedef struct { int id; tag_t tag; } labelled_t;
  typedef struct { int items [$]; } box_t;

  class Kinds;
    bit b;
    pair_t pair;
    labelled_t labelled;
    box_t box;
    int fixed [3];
    real r;
    shortreal sr;
    string s;
    int q [$];
    int d [];
    int aa [int];
    int qq [$][$];
    Node made;
    Node cleared = new;

    function new();
      int empty [$];
      qq.push_back(empty);
    endfunction

    task watch();
      fork
        wait (b) $display("inside bit %0d", $time);
        wait (pair.a == 5) $display("inside struct member %0d", $time);
        wait (labelled.tag.name == "go") $display("inside nested string %0d", $time);
        wait (box.items.size() == 1) $display("inside queue in struct %0d", $time);
        wait (fixed[1] == 5) $display("inside fixed array %0d", $time);
        wait (r == 0.5) $display("inside real %0d", $time);
        wait (sr == 0.5) $display("inside shortreal %0d", $time);
        wait (s == "go") $display("inside string %0d", $time);
        wait (q.size() == 1) $display("inside queue %0d", $time);
        wait (d.size() == 2) $display("inside dynamic array %0d", $time);
        wait (aa.num() == 1) $display("inside associative array %0d", $time);
        wait (qq[0].size() == 1) $display("inside queue of queues %0d", $time);
        wait (made != null) $display("inside handle set %0d", $time);
        wait (cleared == null) $display("inside handle cleared %0d", $time);
      join
    endtask

    function void write(int kind);
      case (kind)
        1: begin b = 1; pair.b = 5; end
        2: pair.a = 5;
        3: labelled.tag.name = "go";
        4: box.items.push_back(1);
        6: fixed[1] = 5;
        7: r = 0.5;
        8: sr = 0.5;
        9: s = "go";
        10: q.push_back(1);
        11: d = new[2];
        12: aa[7] = 1;
        13: qq[0].push_back(1);
        14: made = new;
        15: cleared = null;
      endcase
    endfunction
  endclass

  Kinds first = new, second = new;

  function void write_first(int kind);
    case (kind)
      1: begin first.b = 1; first.pair.b = 5; end
      2: first.pair.a = 5;
      3: first.labelled.tag.name = "go";
      4: first.box.items.push_back(1);
      6: first.fixed[1] = 5;
      7: first.r = 0.5;
      8: first.sr = 0.5;
      9: first.s = "go";
      10: first.q.push_back(1);
      11: first.d = new[2];
      12: first.aa[7] = 1;
      13: first.qq[0].push_back(1);
      14: first.made = new;
      15: first.cleared = null;
    endcase
  endfunction

  initial second.watch();
  initial
    fork
      wait (first.b) $display("outside bit %0d", $time);
      wait (first.pair.a == 5) $display("outside struct member %0d", $time);
      wait (first.labelled.tag.name == "go") $display("outside nested string %0d", $time);
      wait (first.box.items.size() == 1) $display("outside queue in struct %0d", $time);
      wait (first.fixed[1] == 5) $display("outside fixed array %0d", $time);
      wait (first.r == 0.5) $display("outside real %0d", $time);
      wait (first.sr == 0.5) $display("outside shortreal %0d", $time);
      wait (first.s == "go") $display("outside string %0d", $time);
      wait (first.q.size() == 1) $display("outside queue %0d", $time);
      wait (first.d.size() == 2) $display("outside dynamic array %0d", $time);
      wait (first.aa.num() == 1) $display("outside associative array %0d", $time);
      wait (first.qq[0].size() == 1) $display("outside queue of queues %0d", $time);
      wait (first.made != null) $display("outside handle set %0d", $time);
      wait (first.cleared == null) $display("outside handle cleared %0d", $time);
    join

  initial
    for (int kind = 1; kind <= 15; kind++) begin
      #1 write_first(kind);
      #1 second.write(kind);
    end
endmodule
