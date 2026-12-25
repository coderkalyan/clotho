// 7.2, 6.3.1: a member of a structure held in a queue, a dynamic array or an associative
// array keeps its x and z bits.
module test;
  typedef struct {
    logic [3:0] f;
  } rec_t;

  rec_t q [$];
  rec_t d [];
  rec_t a [int];
  logic [3:0] from_q, from_d, from_a;

  initial begin
    q.push_back(rec_t'{f: 4'bz1x0});
    d = new[1];
    d[0].f = 4'b1zx0;
    a[3].f = 4'bzx01;
    from_q = q[0].f;
    from_d = d[0].f;
    from_a = a[3].f;
    $display("queue %b", from_q);
    $display("dynamic %b", from_d);
    $display("associative %b", from_a);
  end
endmodule
