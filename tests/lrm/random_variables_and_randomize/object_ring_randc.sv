// 18.5.8, 18.4.2: the objects to randomize form a set, so each call randomizes
// every object once, however many handles lead to it: around a ring, from either
// end, through a handle to the object itself, and through two handles or two
// elements of an array that refer to one object. A randc variable then takes all 16 values in 16 calls.
class Node;
  randc bit [3:0] c;
  rand Node peer;
endclass

class Pair;
  rand Node left, right;
endclass

class Row;
  rand Node arr [2];
endclass

module top;
  Node a = new;
  Node b = new;
  Node self = new;
  Node shared = new;
  Pair p = new;
  Row r = new;
  bit [15:0] seen_a, seen_b, seen;
  int ok;

  initial begin
    a.peer = b;
    b.peer = a;
    repeat (16) begin
      ok += a.randomize();
      seen_a[a.c] = 1;
      seen_b[b.c] = 1;
    end
    $display("ring from a: ok=%0d a=%h b=%h", ok, seen_a, seen_b);

    ok = 0;
    seen_a = 0;
    seen_b = 0;
    repeat (16) begin
      ok += b.randomize();
      seen_a[a.c] = 1;
      seen_b[b.c] = 1;
    end
    $display("ring from b: ok=%0d a=%h b=%h", ok, seen_a, seen_b);

    self.peer = self;
    ok = 0;
    repeat (16) begin
      ok += self.randomize();
      seen[self.c] = 1;
    end
    $display("itself: ok=%0d seen=%h", ok, seen);

    p.left = shared;
    p.right = shared;
    ok = 0;
    seen = 0;
    repeat (16) begin
      ok += p.randomize();
      seen[shared.c] = 1;
    end
    $display("two handles: ok=%0d seen=%h", ok, seen);

    r.arr[0] = shared;
    r.arr[1] = shared;
    ok = 0;
    seen = 0;
    repeat (16) begin
      ok += r.randomize();
      seen[shared.c] = 1;
    end
    $display("two elements: ok=%0d seen=%h", ok, seen);
  end
endmodule
