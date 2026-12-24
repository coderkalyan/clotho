// 23.3.3.4, 23.3.3.5: a port array is passed on whole, and one element of it alone.
interface bus;
  logic [7:0] v;
endinterface

module leaf_array(bus q[2]);
  initial #1 $display("array %h %h", q[0].v, q[1].v);
endmodule

module leaf_scalar(bus q);
  initial #2 $display("element %h", q.v);
endmodule

module mid(bus p[2]);
  leaf_array a(.q(p));
  leaf_scalar s(.q(p[1]));
endmodule

module top;
  bus arr[2]();
  mid u(.p(arr));
  initial begin
    arr[0].v = 8'h60;
    arr[1].v = 8'h61;
  end
endmodule
