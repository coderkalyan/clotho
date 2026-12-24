// 12.7: the array name may have a package scope.
package p;
  int a [1:2] = '{10, 20};
endpackage

module t;
  initial
    foreach (p::a[i]) $display("%0d %0d", i, p::a[i]);
endmodule
