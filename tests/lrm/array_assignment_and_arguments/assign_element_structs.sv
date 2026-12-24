module top;
  typedef struct {
    string name;
    int q [$];
  } rec_t;
  class thing_c;
    int id;
  endclass
  rec_t rf [2];
  rec_t rd [];
  rec_t rq [$];
  thing_c hf [2];
  thing_c hd [];
  thing_c hq [$];
  initial begin
    rf[1].name = "one";
    rf[1].q = '{1, 2};
    rd = rf;
    rq = rd;
    rq[1].name = "two";
    rq[1].q.push_back(3);
    $display("source: %s %0d", rd[1].name, rd[1].q.size());
    $display("copy: %s %0d: %0d %0d %0d", rq[1].name, rq[1].q.size(),
             rq[1].q[0], rq[1].q[1], rq[1].q[2]);
    hf[1] = new;
    hd = hf;
    hq = hd;
    hf[1].id = 7;
    $display("handles: %b %0d", hq[0] == null, hq[1].id);
    $finish;
  end
endmodule
