// 10.3.3 b: a pending update is descheduled only if the new value of the right-hand side
// "differs from the value currently scheduled to propagate". Evaluations that leave a queue,
// a dynamic or associative array, or a structure holding one as it was do not restart its
// delay.
module top;
  typedef struct { int k; int q[$]; } rec_t;
  rec_t s, so;
  int d [], dd [];
  int a [int], ao [int];
  int q [$], qo [$];
  bit other = 0;
  assign #5 so = s;
  assign #5 dd = d;
  assign #5 ao = a;
  assign #5 qo = {q, other};

  task show;
    $display("%0d %0d %0d %0d %0d %p", $time, so.k, so.q.size(), dd.size(), ao.num(), qo);
  endtask

  initial begin
    #10;
    s = '{1, '{2}};
    d = '{3};
    a[4] = 5;
    q = '{6};
    repeat (4) begin
      #2 s = '{1, '{2}};
      d = '{3};
      a[4] = 5;
      q = '{6};
    end
  end

  initial begin
    #14 show;
    #2 show;
  end
endmodule
