// 12.7, 12.8, 13.4.3: loops and jumps behave the same at elaboration.
module t;
  function automatic int with_for(int n);
    int sum;
    sum = 0;
    for (int i = 0; i < n; i++) begin
      if (i == 1) continue;
      if (i == 4) break;
      sum += i;
    end
    return sum;
  endfunction

  function automatic int with_repeat(int n);
    int product;
    product = 1;
    repeat (n) product *= 2;
    return product;
  endfunction

  function automatic int with_foreach(bit [3:0] v);
    int sum;
    sum = 0;
    foreach (v[i])
      if (v[i]) sum += i;
    return sum;
  endfunction

  function automatic int with_while(int n);
    int steps;
    steps = 0;
    while (n > 1) begin
      n /= 2;
      steps++;
    end
    return steps;
  endfunction

  function automatic int with_do(int n);
    int steps;
    steps = 0;
    do begin
      n -= 4;
      steps++;
    end while (n > 0);
    return steps;
  endfunction

  function automatic int with_forever(int n);
    int root;
    root = 0;
    forever begin
      root++;
      if (root * root >= n) return root;
    end
  endfunction

  localparam int FOR = with_for(10);
  localparam int REPEAT = with_repeat(5);
  localparam int FOREACH = with_foreach(4'b1010);
  localparam int WHILE = with_while(9);
  localparam int DO = with_do(0);
  localparam int FOREVER = with_forever(17);

  initial begin
    $display("for %0d", FOR);
    $display("repeat %0d", REPEAT);
    $display("foreach %0d", FOREACH);
    $display("while %0d", WHILE);
    $display("do %0d", DO);
    $display("forever %0d", FOREVER);
  end
endmodule
