// LRM 10.4.2, 25.9: two nonblocking assignments of a container, one by the instance's name and one
// through a handle to it, are performed in the order they were executed.
interface ifc;
  int q[$];
  int d[];
  int a[int];
endinterface

module top;
  ifc i[2]();
  virtual ifc v = i[1];
  int d1[] = '{1}, d2[] = '{1, 2};
  int a1[int] = '{1: 1}, a2[int] = '{1: 1, 2: 2};

  initial begin
    #1;
    i[1].q <= '{1, 2, 3};
    v.q <= '{1};
    #1 $display("%0d", i[1].q.size());
    v.q <= '{1};
    i[1].q <= '{1, 2};
    #1 $display("%0d %0d", i[1].q.size(), i[0].q.size());
    i[1].d <= d1;
    v.d <= d2;
    i[1].a <= a1;
    v.a <= a2;
    #1 $display("%0d %0d", i[1].d.size(), i[1].a.num());
    v.d <= d2;
    i[1].d <= d1;
    v.a <= a2;
    i[1].a <= a1;
    #1 $display("%0d %0d", i[1].d.size(), i[1].a.num());
  end
endmodule
