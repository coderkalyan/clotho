// Unpacked arrays are equivalent when sizes and element types are, whatever the bounds; their
// elements correspond from left to right, in a comparison and through a reference.
module top;
  typedef bit [10:1] uint10;
  bit [9:0] A [0:5];
  bit [1:10] B [6];
  uint10 C [6:1];
  int d [];
  bit signed [31:0] e [];
  function automatic int total(ref bit [9:0] v [0:5]);
    int sum = 0;
    foreach (v[i]) sum += v[i];
    return sum;
  endfunction
  function automatic void set_first(ref bit [9:0] v [0:5]);
    v[0] = 9;
  endfunction
  function automatic int dynamic_total(ref int v []);
    int sum = 0;
    foreach (v[i]) sum += v[i];
    return sum;
  endfunction
  initial begin
    A = '{1, 2, 3, 4, 5, 6};
    B = '{default: 2};
    C = '{1, 2, 3, 4, 5, 6};
    $display("total %0d %0d %0d", total(A), total(B), total(C));
    $display("equal %b %b", A == B, A == C);
    set_first(C);
    $display("first %0d %0d", C[6], C[1]);
    d = '{7, 8};
    e = '{7, 8};
    $display("dynamic %0d %0d %b", dynamic_total(d), dynamic_total(e), d == e);
  end
endmodule
