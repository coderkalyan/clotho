// A constraint can use the members of a packed struct. An enum member of it is not limited
// to the named values (18.4).
module t;
  typedef enum bit [1:0] {A = 0, B = 3} e_t;

  typedef struct packed {
    e_t e;
    bit [7:0] n;
  } s_t;

  class C;
    rand s_t s;
    constraint c { s.e != A; s.n == 200; }
  endclass

  C c;
  bit seen[4];
  bit failed;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1 || c.s.n != 200) failed = 1;
      seen[c.s.e] = 1;
    end
    $display("failed: %0d", failed);
    $write("s.e:");
    foreach (seen[i]) if (seen[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
