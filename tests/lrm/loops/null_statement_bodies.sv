// 12.7, Syntax 12-5: for, while, do and repeat take a null statement as body and
// still evaluate their controls; foreach takes an empty block.
module t;
  int i, n;
  int a [2];

  function bit advance();
    n++;
    return n < 3;
  endfunction

  initial begin
    for (i = 0; i < 4; i++) ;
    $display("for %0d", i);
    n = 0;
    while (advance()) ;
    $display("while %0d", n);
    n = 0;
    do ; while (advance());
    $display("do %0d", n);
    repeat (2) ;
    $display("repeat");
    foreach (a[k]) begin end
    $display("foreach");
  end
endmodule
