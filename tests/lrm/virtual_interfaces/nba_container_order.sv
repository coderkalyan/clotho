// LRM 10.4.2, 25.9: two nonblocking assignments of a queue, one by the instance's name and one
// through a handle to it, are performed in the order they were executed.
interface ifc;
  int q[$];
endinterface

module top;
  ifc i[2]();
  virtual ifc v = i[1];

  initial begin
    #1;
    i[1].q <= '{1, 2, 3};
    v.q <= '{1};
    #1 $display("%0d", i[1].q.size());
    v.q <= '{1};
    i[1].q <= '{1, 2};
    #1 $display("%0d %0d", i[1].q.size(), i[0].q.size());
  end
endmodule
