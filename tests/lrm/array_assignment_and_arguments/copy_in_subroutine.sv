// 7.6, 10.4.1: an assignment of an element or property to another of the same type copies its
// value, whatever variables the two belong to, and a copy of storage onto itself leaves it as it
// is. The stack of a subroutine does not grow with the number or size of the copies.
module top;
  typedef int block_t [262144];
  typedef struct {
    string name;
    string tags [2];
    int q [$];
    int d [];
    int m [string];
  } entry_t;
  class holder;
    entry_t e;
  endclass

  block_t x [13];
  entry_t mem [2];
  entry_t q [$];
  holder h, k;
  int i = 0, j = 0;

  function automatic void shift();
    x[0] = x[1];
    x[1] = x[2];
    x[2] = x[3];
    x[3] = x[4];
    x[4] = x[5];
    x[5] = x[6];
    x[6] = x[7];
    x[7] = x[8];
    x[8] = x[9];
    x[9] = x[10];
    x[10] = x[11];
    x[11] = x[12];
  endfunction

  function automatic void show(input string what, input entry_t e);
    $display("%s: %s %s %s %0d %0d %0d", what, e.name, e.tags[0], e.tags[1],
             e.q[1], e.d[0], e.m["k"]);
  endfunction

  initial begin
    foreach (x[n]) x[n][262143] = n;
    shift();
    $display("shifted: %0d %0d %0d", x[0][262143], x[11][262143], x[12][262143]);
    mem[0].name = "a long enough name to live on the heap";
    mem[0].tags = '{"x", "y"};
    mem[0].q = '{1, 2};
    mem[0].d = '{3};
    mem[0].m["k"] = 4;
    mem[i] = mem[j];
    show("element", mem[0]);
    h = new;
    k = h;
    h.e = mem[0];
    h.e = k.e;
    show("property", h.e);
    q.push_back(h.e);
    q[i] = q[j];
    show("queue element", q[0]);
    mem[1] = mem[0];
    mem[1] = mem[1];
    show("copy", mem[1]);
  end
endmodule
