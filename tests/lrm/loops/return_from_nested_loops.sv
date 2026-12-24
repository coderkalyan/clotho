// 12.8: return leaves every loop around it along with the function.
module t;
  int grid [2][2] = '{'{1, 2}, '{3, 4}};

  function void find(int wanted);
    for (int pass = 0; pass < 2; pass++)
      foreach (grid[r, c])
        if (grid[r][c] == wanted) begin
          $display("%0d at %0d %0d in pass %0d", wanted, r, c, pass);
          return;
        end
    $display("no %0d", wanted);
  endfunction

  initial begin
    find(3);
    find(9);
  end
endmodule
