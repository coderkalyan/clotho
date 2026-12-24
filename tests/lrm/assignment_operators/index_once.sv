// 11.4.1, 11.4.2, 11.3.6: the index of a target is evaluated once, for the read, the write and
// the value together, whatever kind of target it selects.
module top;
  int calls, y;
  int a[4];
  logic [15:0] v;
  logic [3:0] p[4];
  logic [3:0] b;
  int m[int];
  int q[$];
  string s;
  function automatic int idx();
    calls++;
    return calls;
  endfunction
  initial begin
    calls = 0;
    a = '{0, 10, 20, 30};
    y = (a[idx()] = 7);
    $display("assign calls=%0d y=%0d a=%0d %0d %0d %0d", calls, y, a[0], a[1], a[2], a[3]);
    calls = 0;
    a = '{0, 10, 20, 30};
    a[idx()] += 5;
    $display("compound calls=%0d a=%0d %0d %0d %0d", calls, a[0], a[1], a[2], a[3]);
    calls = 0;
    a = '{0, 10, 20, 30};
    y = a[idx()]++;
    $display("increment calls=%0d y=%0d a=%0d %0d %0d %0d", calls, y, a[0], a[1], a[2], a[3]);
    calls = 0;
    v = 16'h1234;
    v[idx() * 4 +: 4]++;
    $display("part-select calls=%0d v=%h", calls, v);
    calls = 0;
    p = '{0, 1, 2, 3};
    b = 0;
    y = ({p[idx()], b} += 8'h11);
    $display("concat calls=%0d y=%0d p=%0d %0d %0d %0d b=%0d", calls, y, p[0], p[1], p[2], p[3], b);
    calls = 0;
    y = m[idx()]++;
    $display("associative calls=%0d y=%0d m[1]=%0d num=%0d", calls, y, m[1], m.num());
    calls = 0;
    q = '{10, 20, 30};
    q[idx()] += 5;
    $display("queue calls=%0d q=%0d %0d %0d", calls, q[0], q[1], q[2]);
    calls = 0;
    s = "abc";
    y = s[idx()]++;
    $display("string calls=%0d y=%0d s=%s", calls, y, s);
  end
endmodule
