// 7.5.1, 6.21: new[] in the declaration of an automatic array is evaluated on every call,
// with the size and the source of that moment.
module test;
  int s[];

  function int extra();
    return 1;
  endfunction

  function automatic void show(int n);
    int a[] = new[n + extra()](s);
    int b[] = new[n + extra()];
    $write("%0d source %0d:", n, a.size());
    for (int i = 0; i < a.size(); i++) $write(" %0d", a[i]);
    $write("\n%0d plain %0d:", n, b.size());
    for (int i = 0; i < b.size(); i++) $write(" %0d", b[i]);
    $write("\n");
    for (int i = 0; i < b.size(); i++) b[i] = 6;
  endfunction

  initial begin
    s = new[3];
    s[0] = 7;
    s[1] = 8;
    s[2] = 9;
    show(4);
    show(2);
    show(1);
    show(-1);
    s = new[1];
    s[0] = 4;
    show(2);
  end
endmodule
