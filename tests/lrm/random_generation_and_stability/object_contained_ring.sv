// 18.15, 18.5.8: every object a call reaches, at any depth, is randomized with
// the RNG of the object whose randomize() is called, whichever object of a ring
// that is. The RNGs of the others do not advance. The objects take successive
// values of that RNG, not the same ones. A correct simulator fails with
// probability below 2**-125.
module top;
  typedef bit [3:0][31:0] seq_t;

  class Node;
    rand int v;
    rand Node next;
  endclass

  typedef struct packed {
    seq_t a, b, c;
  } all_t;

  Node  a, b, c;
  all_t s1, s2, s3;

  task seed(int seed_a, int seed_b, int seed_c);
    a.srandom(seed_a);
    b.srandom(seed_b);
    c.srandom(seed_c);
  endtask

  function automatic all_t draw(Node start);
    all_t s;
    for (int i = 0; i < 4; i++) begin
      void'(start.randomize());
      s.a[i] = a.v;
      s.b[i] = b.v;
      s.c[i] = c.v;
    end
    return s;
  endfunction

  initial begin
    a = new;
    b = new;
    c = new;
    a.next = b;
    b.next = c;
    c.next = a;
    seed(1, 7, 8);
    s1 = draw(a);
    seed(1, 17, 18);
    s2 = draw(a);
    seed(2, 7, 8);
    s3 = draw(a);
    $display("called on a, follows a: %b", s1 == s2);
    $display("another seed of a differs: %b %b %b", s1.a != s3.a, s1.b != s3.b,
             s1.c != s3.c);
    $display("objects differ: %b", s1.a != s1.b && s1.b != s1.c && s1.a != s1.c);
    seed(7, 1, 8);
    s1 = draw(b);
    seed(17, 1, 18);
    s2 = draw(b);
    $display("called on b, follows b: %b", s1 == s2);
    seed(4, 5, 6);
    s1 = draw(c);
    seed(4, 5, 6);
    void'(draw(a));
    void'(draw(b));
    s2 = draw(c);
    $display("RNG of c unchanged: %b", s1 == s2);
  end
endmodule
