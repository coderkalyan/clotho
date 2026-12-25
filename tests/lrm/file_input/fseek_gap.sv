// 21.3.5: after a write beyond the end of the data, the gap reads as zero.
module top;
  integer fd, code, i;
  initial begin
    fd = $fopen("file_input_fseek_gap.txt", "wb");
    $fwrite(fd, "ab");
    code = $fseek(fd, 4, 0);
    $display("fseek %0d", code);
    $fwrite(fd, "c");
    $fclose(fd);
    fd = $fopen("file_input_fseek_gap.txt", "rb");
    for (i = 0; i < 6; i = i + 1) begin
      code = $fgetc(fd);
      $display("%0d", code);
    end
    $fclose(fd);
  end
endmodule
