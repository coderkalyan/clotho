// 10.4.2, 9.4.5: a nonblocking assignment to a queue or dynamic array evaluates its source when
// the statement executes, whether that is an element, a call, or a value built for the statement,
// and the source keeps what it holds.
module top;
  typedef int iq [$];
  iq q, r = '{1, 2};
  iq qq [$] = '{'{3, 4}, '{5}};
  iq aq [string];
  int d [], dd [][];
  int bounded [$:1];
  int i = 1, e = 9, big = 7;
  integer x = 'x;
  event go;

  function automatic iq tail(int n);
    iq out = '{n, n + 1};
    return out;
  endfunction

  task automatic later(int n);
    q <= #(n) tail(n);
    #(n + 1) $display("%0d %p", n, q);
  endtask

  initial begin
    dd = new[1];
    dd[0] = '{7, 8};
    q <= qq[i];
    d <= dd[0];
    #1 $display("%p %p %p %p", q, d, qq, dd[0]);
    q <= #1 qq[0];
    d <= @go dd[0];
    qq[0].push_back(100);
    dd[0][0] = 100;
    #2 -> go;
    #1 $display("%p %p", q, d);
    // An element that is not there is the default, an empty queue.
    q <= qq[big];
    #1 $display("%0d", q.size());
    q = '{1};
    q <= qq[x];
    #1 $display("%0d", q.size());
    q = '{1};
    q <= aq["none"];
    #1 $display("%0d %0d", q.size(), aq.num());
    q <= tail(20);
    r <= #1 tail(30);
    #2 $display("%p %p", q, r);
    q <= q;
    #1 $display("%p", q);
    q <= {q, e};
    e = 0;
    #1 $display("%p", q);
    q <= #1 q[1:$];
    q.push_back(50);
    #2 $display("%p", q);
    q <= '{40, 41};
    #1 $display("%p", q);
    bounded <= qq[0];
    #1 $display("%p %p", bounded, qq[0]);
    bounded <= #1 tail(60);
    #2 $display("%p", bounded);
    fork
      later(3);
      later(1);
    join
  end
endmodule
